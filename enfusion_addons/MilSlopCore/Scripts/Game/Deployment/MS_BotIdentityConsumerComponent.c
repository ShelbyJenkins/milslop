// Optional presentation consumer supplied by the world composition. Modes
// attach their bot provider without depending on a cosmetic implementation;
// the host's match lifecycle opens and closes each round's bot colors.
class MS_BotIdentityConsumerComponentClass : SCR_BaseGameModeComponentClass {}
class MS_BotIdentityConsumerComponent : SCR_BaseGameModeComponent
{
	void SetBotProvider(MS_BotSpawnProviderComponent provider) {}
	void AcquireRoundBotColors() {}
	void ReleaseRoundBotColors() {}

	bool TryGetBotColor(string botKey, out int packedColor)
	{
		packedColor = 0;
		return false;
	}
}
