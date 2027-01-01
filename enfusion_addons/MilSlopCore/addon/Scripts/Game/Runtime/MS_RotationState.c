// Only values cross a scenario reload; world objects belong to their old host.
class MS_RotationState : JsonApiStruct
{
	string m_sWorldId;
	int m_iEpoch;
	int m_iMatchSequence;
	int m_iGeneration;
	int m_iCompletedMatches;
	string m_sLastEntryId;
	string m_sQueuedEntry;
	bool m_bAdminPick;
	// JsonApiStruct omits maps. These arrays store the same entries by index.
	ref array<string> m_aEntryIds = {};
	ref array<float> m_aTurns = {};
	ref array<string> m_aExpectedPeers = {};

	void MS_RotationState()
	{
		RegV("m_sWorldId");
		RegV("m_iEpoch");
		RegV("m_iMatchSequence");
		RegV("m_iGeneration");
		RegV("m_iCompletedMatches");
		RegV("m_sLastEntryId");
		RegV("m_sQueuedEntry");
		RegV("m_bAdminPick");
		RegV("m_aEntryIds");
		RegV("m_aTurns");
		RegV("m_aExpectedPeers");
	}
}
