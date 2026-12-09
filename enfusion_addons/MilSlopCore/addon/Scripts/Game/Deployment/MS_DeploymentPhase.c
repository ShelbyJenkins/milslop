enum MS_EMatchPhase
{
	MS_MATCH_PHASE_INVALID = 0,
	MS_MATCH_PHASE_PREPARING,
	MS_MATCH_PHASE_LIVE,
	MS_MATCH_PHASE_COMPLETE,
	// Appended to preserve the replicated numeric values of LIVE and COMPLETE.
	MS_MATCH_PHASE_STARTING
}
