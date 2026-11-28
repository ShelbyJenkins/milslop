// Warm-up presentation deliberately reveals no team. Staged bodies are spawned
// from a neutral Mil Slop staging character prefab, which wears the whole
// warm-up outfit and carries its pocket kit as authored prefab data, so no
// runtime inventory operation ever dresses a body. A host may select a staging
// prefab per player and decorate its presentation through the applied event
// below; the reusable mode owns neither decision. Combat bodies are created
// fresh from the faction loadout at round start and are never touched here.
//
// Staging is unarmed on purpose: warm-up is damage-disabled, so a weapon buys
// nothing, and the staging prefab simply authors none.

void MS_WarmupLoadoutAppliedInvokerMethod(
	int playerId,
	IEntity playerEntity);
typedef func MS_WarmupLoadoutAppliedInvokerMethod;
typedef ScriptInvokerBase<MS_WarmupLoadoutAppliedInvokerMethod>
	MS_WarmupLoadoutAppliedInvoker;

[ComponentEditorProps(category: "GameScripted/Mil Slop", description: "Declares the neutral Mil Slop staging character used for every warm-up body.")]
class MS_WarmupLoadoutComponentClass : SCR_BaseGameModeComponentClass
{
}

class MS_WarmupLoadoutComponent : SCR_BaseGameModeComponent
{
	[Attribute("0", UIWidgets.CheckBox, "Stage warm-up bodies as the neutral Mil Slop character instead of the player's faction loadout.", category: "Mil Slop Warm-up Loadout")]
	protected bool m_bEnabled;

	[Attribute("", UIWidgets.ResourceNamePicker, "Fully dressed neutral staging character. A host may substitute a child that wears a presentation-enabled garment.", "et", category: "Mil Slop Warm-up Loadout")]
	protected ResourceName m_rWarmupCharacterPrefab;

	[Attribute("0", UIWidgets.CheckBox, "Require the host integration to select a warm-up character prefab for each player. When enabled, spawning waits until that selection is available.", category: "Mil Slop Warm-up Loadout")]
	protected bool m_bRequirePlayerCharacterPrefab;

	protected ref MS_WarmupLoadoutAppliedInvoker m_OnWarmupLoadoutApplied;
	protected ref map<int, ResourceName> m_mPlayerCharacterPrefabs =
		new map<int, ResourceName>();
	protected bool m_bIsProxy;

	static MS_WarmupLoadoutComponent GetInstance()
	{
		if (!GetGame() || !GetGame().GetGameMode())
			return null;

		return MS_WarmupLoadoutComponent.Cast(
			GetGame().GetGameMode().FindComponent(MS_WarmupLoadoutComponent)
		);
	}

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		RplComponent rpl = RplComponent.Cast(owner.FindComponent(RplComponent));
		m_bIsProxy = rpl && rpl.IsProxy();
	}

	bool RequiresPlayerCharacterPrefab()
	{
		return m_bRequirePlayerCharacterPrefab;
	}

	bool IsEnabled()
	{
		return m_bEnabled;
	}

	ResourceName GetWarmupCharacterPrefab(int playerId)
	{
		if (playerId > 0 && m_mPlayerCharacterPrefabs.Contains(playerId))
			return m_mPlayerCharacterPrefabs.Get(playerId);

		if (m_bRequirePlayerCharacterPrefab)
			return "";

		return m_rWarmupCharacterPrefab;
	}

	// Generic host hook: the mode deliberately treats this as an opaque prefab
	// choice and has no dependency on the identity system that produced it.
	bool SetWarmupCharacterPrefabForPlayer(
		int playerId,
		ResourceName characterPrefab)
	{
		if (m_bIsProxy || playerId <= 0 || characterPrefab.IsEmpty())
			return false;

		m_mPlayerCharacterPrefabs.Set(playerId, characterPrefab);
		return true;
	}

	void ClearWarmupCharacterPrefabForPlayer(int playerId)
	{
		if (m_bIsProxy || playerId <= 0)
			return;

		m_mPlayerCharacterPrefabs.Remove(playerId);
	}

	void ClearWarmupCharacterPrefabSelections()
	{
		if (!m_bIsProxy)
			m_mPlayerCharacterPrefabs.Clear();
	}

	bool IsWarmupCharacterForPlayer(int playerId, IEntity playerEntity)
	{
		if (!playerEntity || playerEntity.IsDeleted())
			return false;

		ResourceName expectedPrefab = GetWarmupCharacterPrefab(playerId);
		return !expectedPrefab.IsEmpty()
			&& GetEntityPrefabName(playerEntity) == expectedPrefab;
	}

	MS_WarmupLoadoutAppliedInvoker GetOnWarmupLoadoutApplied()
	{
		if (!m_OnWarmupLoadoutApplied)
			m_OnWarmupLoadoutApplied = new MS_WarmupLoadoutAppliedInvoker();

		return m_OnWarmupLoadoutApplied;
	}

	// The staged body already wears its authored outfit; the only remaining
	// presentation. Repeated calls for the same body re-announce and stay
	// cheap, so an order-independent caller needs no guard.
	bool ApplyWarmupLoadout(int playerId, IEntity playerEntity, string reason)
	{
		if (m_bIsProxy || !m_bEnabled)
			return true;

		if (playerId <= 0 || !playerEntity || playerEntity.IsDeleted())
			return false;

		PrintFormat(
			"MS_WARMUP_LOADOUT event=staged playerId=%1 entity=%2 context=%3",
			playerId,
			playerEntity,
			reason,
			level: LogLevel.DEBUG
		);
		NotifyWarmupLoadoutApplied(playerId, playerEntity);
		return true;
	}

	// Announced at body creation as well, so per-player presentation is in
	// place while the body waits unpossessed for its cohort.
	bool PrestageWarmupLoadout(int playerId, IEntity playerEntity)
	{
		return ApplyWarmupLoadout(playerId, playerEntity, "warmup_prestage");
	}

	protected string GetEntityPrefabName(IEntity entity)
	{
		if (!entity)
			return "";

		EntityPrefabData prefabData = entity.GetPrefabData();
		if (!prefabData)
			return "";

		return prefabData.GetPrefabName();
	}

	protected void NotifyWarmupLoadoutApplied(
		int playerId,
		IEntity playerEntity)
	{
		if (!m_OnWarmupLoadoutApplied)
			return;

		m_OnWarmupLoadoutApplied.Invoke(
			playerId,
			playerEntity
		);
	}
}
