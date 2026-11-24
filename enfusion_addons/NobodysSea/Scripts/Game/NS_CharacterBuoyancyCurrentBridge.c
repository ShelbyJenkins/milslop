// Character buoyancy reports actual water transitions to the world current
// controller. A controller created later seeds its swimmers from the
// base-game registry, which lists every Character_Base character.
modded class SCR_CharacterBuoyancyComponent
{
	static void NS_ReplayWetCurrent()
	{
		foreach (SCR_ChimeraCharacter character : SCR_CharacterRegistrationComponent.GetChimeraCharacters())
		{
			if (!character)
				continue;
			SCR_CharacterBuoyancyComponent buoyancy = SCR_CharacterBuoyancyComponent.Cast(character.FindComponent(SCR_CharacterBuoyancyComponent));
			if (buoyancy && buoyancy.IsInWater())
				NS_CurrentComponent.NotifyCharacterWaterState(character, true);
		}
	}

	override void OnEnterWater()
	{
		super.OnEnterWater();
		NS_CurrentComponent.NotifyCharacterWaterState(GetOwner(), true);
	}

	override void OnExitWater()
	{
		super.OnExitWater();
		NS_CurrentComponent.NotifyCharacterWaterState(GetOwner(), false);
	}
}
