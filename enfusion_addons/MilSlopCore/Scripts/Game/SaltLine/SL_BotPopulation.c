// Server-owned logical bot population state. Salt Line intentionally does not
// retain an IEntity reference: the consuming game mode owns physical actors,
// while this service owns stable logical slots, their opaque team keys, and
// their desired activation state.

class SL_BotSlot
{
	string botKey;
	string teamKey;
	string teamName;
	int slotIndex;
	bool desired;
	bool actorPresent;

	void SL_BotSlot()
	{
		botKey = "";
		teamName = "";
	}

	SL_BotSlot CreateRuntimeCopy()
	{
		SL_BotSlot copy = new SL_BotSlot();
		copy.botKey = botKey;
		copy.teamKey = teamKey;
		copy.teamName = teamName;
		copy.slotIndex = slotIndex;
		copy.desired = desired;
		copy.actorPresent = actorPresent;
		return copy;
	}
}

class SL_TeamBotPopulation
{
	string teamKey;
	string teamName;
	int hardLimit;
	int assignedHumanCount;
	int replacementBotCount;
	int desiredReplacementBotCount;
	int presentReplacementBotCount;
	int retirementPendingBotCount;
	int missingDesiredBotActorCount;

	void SL_TeamBotPopulation()
	{
		teamName = "";
	}

	SL_TeamBotPopulation CreateRuntimeCopy()
	{
		SL_TeamBotPopulation copy = new SL_TeamBotPopulation();
		copy.teamKey = teamKey;
		copy.teamName = teamName;
		copy.hardLimit = hardLimit;
		copy.assignedHumanCount = assignedHumanCount;
		copy.replacementBotCount = replacementBotCount;
		copy.desiredReplacementBotCount = desiredReplacementBotCount;
		copy.presentReplacementBotCount = presentReplacementBotCount;
		copy.retirementPendingBotCount = retirementPendingBotCount;
		copy.missingDesiredBotActorCount = missingDesiredBotActorCount;
		return copy;
	}
}
