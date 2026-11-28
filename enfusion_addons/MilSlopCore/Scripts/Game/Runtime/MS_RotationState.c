// Only values cross a scenario reload; world objects belong to their old host.
class MS_RotationState : JsonApiStruct
{
	string m_sWorldId;
	int m_iEpoch;
	int m_iMatchSequence;
	int m_iGeneration;
	int m_iCompletedMatches;
	ref array<string> m_aRecentEntries = {};
	ref array<string> m_aCycleEntries = {};
	ref array<string> m_aExpectedPeers = {};

	void MS_RotationState()
	{
		RegV("m_sWorldId");
		RegV("m_iEpoch");
		RegV("m_iMatchSequence");
		RegV("m_iGeneration");
		RegV("m_iCompletedMatches");
		RegV("m_aRecentEntries");
		RegV("m_aCycleEntries");
		RegV("m_aExpectedPeers");
	}
}
