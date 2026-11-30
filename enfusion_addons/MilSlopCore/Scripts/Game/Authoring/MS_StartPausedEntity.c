[EntityEditorProps(category: "GameScripted/Mil Slop/Authoring", description: "Workbench Play starts paused, with everything where the editor left it, and the debug camera opens here facing the way this faces. The Pause key resumes and pauses. Delete it to play normally.", color: "0 255 255 255")]
class MS_StartPausedEntityClass : GenericEntityClass
{
}

class MS_StartPausedEntity : GenericEntity
{
	protected bool m_bStarted;

	//------------------------------------------------------------------------------------------------
	void MS_StartPausedEntity(IEntitySource src, IEntity parent)
	{
		if (!SCR_Global.IsEditMode())
			SetEventMask(EntityEvent.FRAME);
	}

	//------------------------------------------------------------------------------------------------
	override void EOnFrame(IEntity owner, float timeSlice)
	{
		SCR_BaseGameMode mode = SCR_BaseGameMode.Cast(GetGame().GetGameMode());
		ChimeraWorld world = ChimeraWorld.CastFrom(owner.GetWorld());
		if (m_bStarted)
		{
			if (!Debug.KeyState(KeyCode.KC_PAUSE))
				return;
			// a held key reports pressed on every frame until it is cleared
			Debug.ClearKey(KeyCode.KC_PAUSE);
			mode.PauseGame(!world.IsGameTimePaused());
			return;
		}
		m_bStarted = true;
		if (!mode || !mode.PauseGame(true))
		{
			ClearEventMask(EntityEvent.FRAME);
			Print("MS_StartPausedEntity: the game cannot be paused here. It needs single-player Play and an SCR_BaseGameMode.", LogLevel.WARNING);
			return;
		}
		world.RegisterEntityToBeUpdatedWhileGameIsPaused(this);
		// the paused player cannot look around, and the debug camera runs while the game is paused
		SCR_DebugCameraCore cameras = SCR_DebugCameraCore.Cast(SCR_DebugCameraCore.GetInstance(SCR_DebugCameraCore));
		if (!cameras)
			return;
		vector transform[4];
		GetWorldTransform(transform);
		cameras.CreateCamera(transform);
	}
}
