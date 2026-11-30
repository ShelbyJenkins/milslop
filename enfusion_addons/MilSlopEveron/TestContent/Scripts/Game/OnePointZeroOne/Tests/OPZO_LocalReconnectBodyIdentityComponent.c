[ComponentEditorProps(category: "GameScripted/OnePointZeroOne/Testing", description: "Test-only stable-ID adapter for real local disconnect and reconnect transport.")]
class OPZO_LocalReconnectBodyIdentityComponentClass : OPZO_TestBodyIdentityComponentClass
{
}

// An unpublished local -server process does not receive a backend Game Identity
// for an external client. This adapter is confined to test worlds and supplies
// one explicit local-session UUID so the real transport disconnect/reconnect
// lifecycle can exercise Core's retained-map behavior. It is not evidence of a
// backend-authenticated connection.
class OPZO_LocalReconnectBodyIdentityComponent : OPZO_TestBodyIdentityComponent
{
	protected static const string SYNTHETIC_STABLE_ID =
		"00bbbddd-0000-4000-8000-000000000001";

	override protected string ResolveTestAuthorityIdentityId(int playerId)
	{
		if (playerId <= 0 || !Replication.IsServer())
			return "";

		return SYNTHETIC_STABLE_ID;
	}

	string ResolveSyntheticConnectionForTesting(int playerId)
	{
		return ResolveTestAuthorityIdentityId(playerId);
	}
}
