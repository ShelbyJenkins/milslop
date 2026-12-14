#ifdef WORKBENCH
enum MS_EWorkbenchPlayAction
{
	MATCHUP,
	PREVIEW_ARENA,
	PREVIEW_MATCHUP,
	BASE_WORLD_ONLY
}

// Only this Play world may consume the editor's one-shot launch intent.
class MS_WorkbenchPlayRequest
{
	protected static ref MS_WorkbenchPlayRequest s_Request;
	protected BaseWorld m_EditorWorld;
	protected BaseWorld m_PlayWorld;
	protected EntityID m_TargetId;
	protected MS_EWorkbenchPlayAction m_Action;
	protected bool m_bIncludeWarmup;
	protected bool m_bStartInGameMaster;
	int m_iMaximumPlayers;
	int m_iWarmupSeconds = -1;
	int m_iBotSharePercent;

	static MS_WorkbenchPlayRequest Arm(WorldEditorAPI api, IEntitySource target,
		MS_EWorkbenchPlayAction action, bool warmup, bool gameMaster, int maximumPlayers, int botSharePercent)
	{
		s_Request = new MS_WorkbenchPlayRequest();
		s_Request.m_EditorWorld = api.GetWorld();
		if (target) s_Request.m_TargetId = target.GetID();
		s_Request.m_Action = action;
		s_Request.m_bIncludeWarmup = warmup;
		s_Request.m_bStartInGameMaster = gameMaster;
		s_Request.m_iMaximumPlayers = maximumPlayers;
		s_Request.m_iBotSharePercent = botSharePercent;
		return s_Request;
	}

	static MS_WorkbenchPlayRequest Get()
	{
		if (!s_Request || !GetGame() || !GetGame().InPlayMode()) return null;
		WorldEditor editor = Workbench.GetModule(WorldEditor);
		if (!editor || !editor.GetApi() || editor.GetApi().GetWorld() != s_Request.m_EditorWorld)
		{
			Clear();
			return null;
		}
		BaseWorld world = GetGame().GetWorld();
		if (!world || world == s_Request.m_EditorWorld) return null;
		if (!s_Request.m_PlayWorld) s_Request.m_PlayWorld = world;
		if (s_Request.m_PlayWorld != world) return null;
		return s_Request;
	}

	static void Clear() { s_Request = null; }
	static void ClearForWorld(BaseWorld world)
	{
		if (s_Request && s_Request.m_PlayWorld == world) Clear();
	}
	static bool IsCurrent(MS_WorkbenchPlayRequest request) { return s_Request && s_Request == request; }
	bool IsClaimed() { return m_PlayWorld != null; }
	bool IsPreview() { return m_Action != MS_EWorkbenchPlayAction.MATCHUP; }
	bool IncludesWarmup() { return m_bIncludeWarmup; }
	bool StartsInGameMaster() { return m_bStartInGameMaster; }
	MS_EWorkbenchPlayAction GetAction() { return m_Action; }
	IEntity GetTarget() { return m_PlayWorld.FindEntityByID(m_TargetId); }
}
#endif
