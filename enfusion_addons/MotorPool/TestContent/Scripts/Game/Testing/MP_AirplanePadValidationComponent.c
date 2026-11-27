[ComponentEditorProps(category: "MotorPool/Testing", description: "Hosted airplane pad review. Use the controls beside the spawn point to request each start as either pilot, then change owners and join late.")]
class MP_AirplanePadValidationComponentClass : MP_PadSpawnTestHarnessComponentClass {}

class MP_AirplanePadValidationComponent : MP_PadSpawnTestHarnessComponent
{
	override protected void InitializeWhenReady()
	{
		super.InitializeWhenReady();
		foreach (MP_PadHarnessRecord record : m_aRecords)
			record.m_bWantsVehicle = false;
	}

	void RequestPilot(string padKey, IEntity pilot)
	{
		if (!Replication.IsServer() || !m_bRunning || !m_Spawner || !pilot) return;
		array<IEntity> occupants = {pilot};
		int playerId = GetGame().GetPlayerManager().GetPlayerIdFromControlledEntity(pilot);
		Faction faction = SCR_FactionManager.SGetPlayerFaction(playerId);
		string team;
		if (faction) team = faction.GetFactionKey();
		MP_EPadRequestStatus status = m_Spawner.TryRequestPadVehicle(padKey, occupants, team, packedColor: GetRequestedColor(), startEngine: true);
		PrintFormat("MP_AIRPLANE_REVIEW event=request pad=%1 player=%2 status=%3", padKey, playerId, status);
	}

	void RequestNewRound()
	{
		if (!Replication.IsServer() || !m_bRunning || !m_Spawner) return;
		StartNextRound();
		Print("MP_AIRPLANE_REVIEW event=round_requested");
	}

	override protected void StartNextRound()
	{
		super.StartNextRound();
		foreach (MP_PadHarnessRecord record : m_aRecords)
			record.m_bWantsVehicle = false;
	}
}

class MP_AirplanePadValidationAction : SCR_ScriptedUserAction
{
	[Attribute("", UIWidgets.EditBox, "Authored pad key; empty requests the next validation round.")]
	protected string m_sPadKey;

	protected MP_AirplanePadValidationComponent GetValidation()
	{
		IEntity mode = GetGame().GetGameMode();
		if (!mode) return null;
		return MP_AirplanePadValidationComponent.Cast(mode.FindComponent(MP_AirplanePadValidationComponent));
	}

	override bool CanBeShownScript(IEntity user)
	{
		ChimeraCharacter pilot = ChimeraCharacter.Cast(user);
		return pilot && !pilot.IsInVehicle() && GetValidation();
	}

	override bool CanBePerformedScript(IEntity user)
	{
		return CanBeShownScript(user) && vector.Distance(user.GetOrigin(), GetOwner().GetOrigin()) <= 3;
	}

	override void PerformAction(IEntity pOwnerEntity, IEntity pUserEntity)
	{
		if (!Replication.IsServer() || pOwnerEntity != GetOwner() || !CanBePerformedScript(pUserEntity)) return;
		MP_AirplanePadValidationComponent validation = GetValidation();
		if (m_sPadKey.IsEmpty()) validation.RequestNewRound();
		else validation.RequestPilot(m_sPadKey, pUserEntity);
	}

	override bool HasLocalEffectOnlyScript() { return false; }
	override bool CheckOnServerFirstScript() { return true; }
	override bool CanBroadcastScript() { return false; }
}
