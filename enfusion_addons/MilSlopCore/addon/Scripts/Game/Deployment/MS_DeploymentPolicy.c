enum MS_EPlayerEntry
{
	ROUND_START,
	LATE_JOIN,
	RESPAWN
}

enum MS_EPlayerAdmission
{
	DEFER,
	ENTER,
	RESPAWN,
	WAIT_FOR_NEXT_MATCH
}

// Installed for one gameplay instance. Warm-up admission belongs to the host.
class MS_DeploymentPolicy
{
	bool UsesIndividualSpawns() { return false; }
	// A mode may complete entry through an existing body instead of placement.
	bool HandlePlayerEntry(int playerId, MS_EPlayerEntry entry) { return false; }
	// True transfers the departing player's body to the mode and prevents deletion.
	bool HandlePlayerDisconnect(int playerId) { return false; }
	MS_EPlayerAdmission GetPlayerAdmission(int playerId, MS_EPlayerEntry entry) { return MS_EPlayerAdmission.WAIT_FOR_NEXT_MATCH; }
}

// Placement, late entry, and respawning are independent mode choices.
class MS_IndividualDeploymentPolicy : MS_DeploymentPolicy
{
	protected bool m_bAllowLateJoins;
	protected bool m_bAllowRespawns;
	void MS_IndividualDeploymentPolicy(bool allowLateJoins, bool allowRespawns)
	{
		m_bAllowLateJoins = allowLateJoins;
		m_bAllowRespawns = allowRespawns;
	}
	override bool UsesIndividualSpawns() { return true; }
	override MS_EPlayerAdmission GetPlayerAdmission(int playerId, MS_EPlayerEntry entry)
	{
		if (entry == MS_EPlayerEntry.ROUND_START) return MS_EPlayerAdmission.ENTER;
		if (entry == MS_EPlayerEntry.LATE_JOIN && m_bAllowLateJoins) return MS_EPlayerAdmission.ENTER;
		if (entry == MS_EPlayerEntry.RESPAWN && m_bAllowRespawns) return MS_EPlayerAdmission.RESPAWN;
		return MS_EPlayerAdmission.WAIT_FOR_NEXT_MATCH;
	}
}
